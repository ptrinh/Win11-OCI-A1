// Included in transform.cpp alongside the video MFT. The host decodes one raw
// AAC-LC access unit per input. Only interleaved PCM16 crosses back to the guest.
#pragma once

struct AudioDecoder final : Object<AudioDecoder, IMFTransform> {
    ~AudioDecoder() { close(); }

    HRESULT initialize() {
        CHECK_HR(MFCreateAttributes(&attributes_, 5));
        CHECK_HR(MFCreateAttributes(&input_attributes_, 1));
        CHECK_HR(MFCreateAttributes(&output_attributes_, 1));
        CHECK_HR(attributes_->SetUINT32(MF_TRANSFORM_ASYNC, FALSE));
        CHECK_HR(attributes_->SetUINT32(MF_SA_D3D_AWARE, FALSE));
        CHECK_HR(attributes_->SetUINT32(MF_SA_D3D11_AWARE, FALSE));
        CHECK_HR(attributes_->SetGUID(MF_TRANSFORM_CATEGORY_Attribute, MFT_CATEGORY_AUDIO_DECODER));
        return attributes_->SetGUID(MFT_TRANSFORM_CLSID_Attribute, CLSID_CMSAACDecMFT);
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
                        MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES;
        // Reserve room for a full AAC access unit, even before output negotiation.
        const DWORD unit = floating_ || !output_ ? 4 : 2;
        info->cbSize = std::max<DWORD>(2048 * channels_ * unit, frame_.bytes / 2 * unit);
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
        CHECK_HR(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
        CHECK_HR(type->SetGUID(MF_MT_SUBTYPE, index ? MEDIASUBTYPE_RAW_AAC1 : MFAudioFormat_AAC));
        CHECK_HR(type->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0));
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
        if (index > 1) return MF_E_NO_MORE_TYPES;
        return pcm_type(index == 1, out);
    }

    HRESULT STDMETHODCALLTYPE SetInputType(DWORD id, IMFMediaType* type, DWORD flags) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (flags & ~MFT_SET_TYPE_TEST_ONLY) return E_INVALIDARG;
        std::lock_guard lock(mutex_);
        Config config;
        if (type) CHECK_HR(read_config(type, config));
        if (flags) return S_OK;
        if (frame_.bytes || !times_.empty() || drain_ != DrainState::Idle)
            return MF_E_TRANSFORM_CANNOT_CHANGE_MEDIATYPE_WHILE_PROCESSING;
        ComPtr<IMFMediaType> input;
        if (type) CHECK_HR(copy_type(type, &input));
        close();
        if (!type || rate_ != config.rate || channels_ != config.channels) output_.Reset();
        input_ = std::move(input);
        rate_ = config.rate;
        channels_ = config.channels;
        config_ = std::move(config);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetOutputType(DWORD id, IMFMediaType* type, DWORD flags) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (flags & ~MFT_SET_TYPE_TEST_ONLY) return E_INVALIDARG;
        std::lock_guard lock(mutex_);
        if (!type) {
            if (!flags) output_.Reset();
            return S_OK;
        }
        if (!input_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        GUID sub;
        if (!audio_type(type, sub) || (sub != MFAudioFormat_PCM && sub != MFAudioFormat_Float)) return MF_E_INVALIDMEDIATYPE;
        const bool floating = sub == MFAudioFormat_Float;
        const UINT32 bits = floating ? 32 : 16, align = channels_ * (bits / 8);
        if (MFGetAttributeUINT32(type, MF_MT_AUDIO_SAMPLES_PER_SECOND, rate_) != rate_ ||
            MFGetAttributeUINT32(type, MF_MT_AUDIO_NUM_CHANNELS, channels_) != channels_ ||
            MFGetAttributeUINT32(type, MF_MT_AUDIO_BITS_PER_SAMPLE, bits) != bits ||
            MFGetAttributeUINT32(type, MF_MT_AUDIO_BLOCK_ALIGNMENT, align) != align ||
            MFGetAttributeUINT32(type, MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate_ * align) != rate_ * align ||
            MFGetAttributeUINT32(type, MF_MT_COMPRESSED, FALSE)) return MF_E_INVALIDMEDIATYPE;
        if (flags) return S_OK;
        ComPtr<IMFMediaType> output;
        CHECK_HR(pcm_type(floating, &output));
        CHECK_HR(type->CopyAllItems(output.Get()));
        output_ = std::move(output);
        floating_ = floating;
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
        if (blocked_ && output_) CHECK_HR(poll());
        *flags = input_ && output_ && accepting() ? MFT_INPUT_STATUS_ACCEPT_DATA : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetOutputStatus(DWORD* flags) override {
        if (!flags) return E_POINTER;
        std::lock_guard lock(mutex_);
        *flags = 0;
        if (input_ && output_) {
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
                if (!session_ || drain_ != DrainState::Idle) return S_OK;
                drain_ = DrainState::Pending;
                return queue_eos();
            case MFT_MESSAGE_COMMAND_FLUSH:
            case MFT_MESSAGE_COMMAND_FLUSH_OUTPUT_STREAM:
                return flush();
            case MFT_MESSAGE_NOTIFY_END_STREAMING:
                close();
                return S_OK;
            case MFT_MESSAGE_SET_D3D_MANAGER:
                return param ? E_NOTIMPL : S_OK;
            default:
                // START_OF_STREAM needs no allocation. END_OF_STREAM precedes DRAIN.
                return S_OK;
        }
    }

    HRESULT STDMETHODCALLTYPE ProcessInput(DWORD id, IMFSample* sample, DWORD flags) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (!sample) return E_POINTER;
        if (flags) return E_INVALIDARG;
        std::lock_guard lock(mutex_);
        if (!input_ || !output_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        if (!accepting()) return MF_E_NOTACCEPTING;

        ComPtr<IMFMediaBuffer> buffer;
        CHECK_HR(sample->ConvertToContiguousBuffer(&buffer));
        Time time{};
        if (FAILED(sample->GetSampleTime(&time.pts))) time.pts = next_time_;
        time.discontinuity = MFGetAttributeUINT32(sample, MFSampleExtension_Discontinuity, FALSE);
        // Carry the fractional tick for runs of untimestamped 44.1 kHz packets.
        const LONGLONG ticks = 10000000LL * config_.samples + (time.discontinuity ? 0 : remainder_);
        const bool inferred = FAILED(sample->GetSampleDuration(&time.duration)) || time.duration <= 0;
        if (inferred) time.duration = ticks / config_.rate;
        CHECK_HR(open());
        BYTE* data;
        DWORD bytes;
        CHECK_HR(buffer->Lock(&data, nullptr, &bytes));
        Request r{.op = Input, .id = session_, .bytes = uint32_t(bytes), .pts = time.pts / 10, .data = uintptr_t(data)};
        const bool sent = data && bytes && bytes <= kCapacity && send(r);
        const HRESULT unlocked = buffer->Unlock();
        if (!sent) return MF_E_INVALID_STREAM_DATA;
        if (r.result == Again) {
            blocked_ = true;
            return MF_E_NOTACCEPTING;
        }
        if (r.result != Ok) return E_FAIL;
        if (times_.size() == 128) times_.pop_front();
        times_.push_back(time);
        remainder_ = inferred ? ticks % config_.rate : 0;
        if (time.pts <= INT64_MAX - time.duration) next_time_ = time.pts + time.duration;
        return unlocked;
    }

    HRESULT STDMETHODCALLTYPE ProcessOutput(DWORD flags, DWORD count, MFT_OUTPUT_DATA_BUFFER* out, DWORD* status) override {
        if (!out || !status) return E_POINTER;
        *status = 0;
        if (count != 1 || (flags & ~MFT_PROCESS_OUTPUT_DISCARD_WHEN_NO_BUFFER)) return E_INVALIDARG;
        if (out->dwStreamID) return MF_E_INVALIDSTREAMNUMBER;
        out->pEvents = nullptr;
        out->dwStatus = 0;
        std::lock_guard lock(mutex_);
        if (!input_ || !output_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        const DWORD started = GetTickCount();
        for (;;) {
            CHECK_HR(poll());
            if (frame_.bytes) break;
            if (drain_ == DrainState::Idle) return MF_E_TRANSFORM_NEED_MORE_INPUT;
            if (GetTickCount() - started >= 2000) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            Sleep(1);
        }
        if (rate_ != frame_.width || channels_ != frame_.height) {
            rate_ = frame_.width;
            channels_ = frame_.height;
            output_.Reset();
            out->dwStatus = MFT_OUTPUT_DATA_BUFFER_FORMAT_CHANGE;
            return MF_E_TRANSFORM_STREAM_CHANGE;
        }
        return deliver(*out);
    }

private:
    struct Config {
        UINT32 rate = 0, channels = 0, samples = 1024;
        std::vector<uint8_t> asc;
    };
    struct Time {
        LONGLONG pts, duration;
        UINT32 discontinuity;
    };
    enum class DrainState { Idle, Pending, Sent };

    std::mutex mutex_;
    ComPtr<IMFAttributes> attributes_, input_attributes_, output_attributes_;
    ComPtr<IMFMediaType> input_, output_;
    Config config_;
    UINT32 rate_ = 0, channels_ = 0;
    uint32_t session_ = 0;
    DrainState drain_ = DrainState::Idle;
    bool blocked_ = false, floating_ = false;
    std::deque<Time> times_;
    LONGLONG next_time_ = 0, remainder_ = 0;
    Request frame_;
    static constexpr uint32_t kPcmBytes = 65536;
    std::unique_ptr<int16_t[]> pcm_;

    static bool audio_type(IMFMediaType* type, GUID& sub) {
        GUID major;
        return SUCCEEDED(type->GetGUID(MF_MT_MAJOR_TYPE, &major)) && major == MFMediaType_Audio &&
               SUCCEEDED(type->GetGUID(MF_MT_SUBTYPE, &sub));
    }

    static HRESULT read_config(IMFMediaType* type, Config& config) {
        GUID sub;
        if (!audio_type(type, sub) || (sub != MFAudioFormat_AAC && sub != MEDIASUBTYPE_RAW_AAC1) ||
            MFGetAttributeUINT32(type, MF_MT_AAC_PAYLOAD_TYPE, 0) != 0) return MF_E_INVALIDMEDIATYPE;
        config.rate = MFGetAttributeUINT32(type, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
        config.channels = MFGetAttributeUINT32(type, MF_MT_AUDIO_NUM_CHANNELS, 0);
        UINT32 n = 0;
        HRESULT hr = type->GetBlobSize(MF_MT_USER_DATA, &n);
        if (FAILED(hr) && hr != MF_E_ATTRIBUTENOTFOUND) return MF_E_INVALIDMEDIATYPE;
        auto& asc = config.asc;
        if (n) {
            // The bridge accepts up to 4096 bytes after stripping the MF extension.
            if (n > 4096 + 12) return MF_E_INVALIDMEDIATYPE;
            asc.resize(n);
            CHECK_HR(type->GetBlob(MF_MT_USER_DATA, asc.data(), n, &n));
            if (n > asc.size()) return MF_E_INVALIDMEDIATYPE;
            asc.resize(n);
            // HEAACWAVEINFO after WAVEFORMATEX is 12 bytes. Some clients pass just ASC.
            if (n >= 12 && !asc[0] && !asc[1]) asc.erase(asc.begin(), asc.begin() + 12);
        }
        static constexpr UINT32 rates[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                           22050, 16000, 12000, 11025, 8000, 7350};
        if (asc.empty()) {
            // Raw LC without a blob can be described by the rate and channel configuration.
            if (!audio_format(config.rate, config.channels) || config.channels == 7) return MF_E_INVALIDMEDIATYPE;
            const UINT32 layout = config.channels == 8 ? 7 : config.channels;
            unsigned index = 0;
            while (index < 13 && rates[index] != config.rate) ++index;
            if (index < 13) {
                asc = {uint8_t(0x10 | (index >> 1)), uint8_t((index << 7) | (layout << 3))};
            } else {
                asc = {0x17, uint8_t(0x80 | (config.rate >> 17)), uint8_t(config.rate >> 9),
                       uint8_t(config.rate >> 1), uint8_t((config.rate << 7) | (layout << 3))};
            }
            return S_OK;
        }
        if (asc.size() < 2 || asc.size() > 4096 || (asc[0] >> 3) != 2) return MF_E_INVALIDMEDIATYPE;
        const unsigned index = ((asc[0] & 7) << 1) | (asc[1] >> 7);
        unsigned tail = 1;
        if (index < 13) config.rate = rates[index];
        else if (index == 15 && asc.size() >= 5) {
            config.rate = ((asc[1] & 127u) << 17) | (asc[2] << 9) | (asc[3] << 1) | (asc[4] >> 7);
            tail = 4;
        } else return MF_E_INVALIDMEDIATYPE;
        const unsigned layout = (asc[tail] >> 3) & 15;
        if (layout > 7) return MF_E_INVALIDMEDIATYPE;
        if (layout) config.channels = layout == 7 ? 8 : layout;
        if (asc[tail] & 4) config.samples = 960;
        return audio_format(config.rate, config.channels) ? S_OK : MF_E_INVALIDMEDIATYPE;
    }

    HRESULT pcm_type(bool floating, IMFMediaType** out) const {
        ComPtr<IMFMediaType> type;
        CHECK_HR(MFCreateMediaType(&type));
        const UINT32 bits = floating ? 32 : 16, align = channels_ * (bits / 8);
        CHECK_HR(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
        CHECK_HR(type->SetGUID(MF_MT_SUBTYPE, floating ? MFAudioFormat_Float : MFAudioFormat_PCM));
        CHECK_HR(type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate_));
        CHECK_HR(type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels_));
        CHECK_HR(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, bits));
        CHECK_HR(type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, align));
        CHECK_HR(type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate_ * align));
        static constexpr UINT32 masks[] = {0, 4, 3, 7, 0x107, 0x37, 0x3F, 0x70F, 0x63F};
        UINT32 mask = channels_ == config_.channels ? MFGetAttributeUINT32(input_.Get(), MF_MT_AUDIO_CHANNEL_MASK, 0) : 0;
        CHECK_HR(type->SetUINT32(MF_MT_AUDIO_CHANNEL_MASK, mask ? mask : masks[channels_]));
        CHECK_HR(type->SetUINT32(MF_MT_COMPRESSED, FALSE));
        CHECK_HR(type->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES, TRUE));
        CHECK_HR(type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE));
        CHECK_HR(type->SetUINT32(MF_MT_SAMPLE_SIZE, align));
        *out = type.Detach();
        return S_OK;
    }

    bool accepting() const { return !blocked_ && !frame_.bytes && drain_ == DrainState::Idle; }

    bool send(Request& r) {
        r.flags |= kAudio;
        const bool ok = call(r);
        if (!ok) {
            session_ = 0;
            reset();
        }
        return ok;
    }

    HRESULT open() {
        if (session_) return S_OK;
        Request r{.op = Open, .width = config_.rate, .height = config_.channels,
                  .bytes = uint32_t(config_.asc.size()), .data = uintptr_t(config_.asc.data())};
        if (!send(r) || r.result != Ok || !(r.id & kAudio)) return MF_E_HW_MFT_FAILED_START_STREAMING;
        session_ = r.id;
        return S_OK;
    }
    void reset() {
        drain_ = DrainState::Idle;
        blocked_ = false;
        frame_ = {};
        times_.clear();
        next_time_ = remainder_ = 0;
    }
    HRESULT flush() {
        reset();
        if (!session_) return S_OK;
        Request r{.op = Flush, .id = session_};
        return send(r) && r.result == Ok ? S_OK : E_FAIL;
    }
    void close() {
        if (session_) {
            Request r{.op = Close, .id = session_};
            send(r);
            session_ = 0;
        }
        reset();
    }
    HRESULT queue_eos() {
        Request r{.op = Drain, .id = session_};
        if (!send(r)) return E_FAIL;
        if (r.result == Ok) drain_ = DrainState::Sent;
        else if (r.result != Again) return E_FAIL;
        return S_OK;
    }

    // A status query may dequeue a frame. Retain it through renegotiation and buffer retries.
    HRESULT poll() {
        if (frame_.bytes || !session_) return S_OK;
        if (!pcm_) {
            pcm_.reset(new (std::nothrow) int16_t[kPcmBytes / 2]);
            if (!pcm_) return E_OUTOFMEMORY;
        }
        Request r{.op = Output, .id = session_, .bytes = kPcmBytes, .data = uintptr_t(pcm_.get())};
        if (!send(r)) return E_FAIL;
        blocked_ = false;
        if (r.result == Again) return drain_ == DrainState::Pending ? queue_eos() : S_OK;
        if (r.result == End && drain_ == DrainState::Sent) return flush();
        if (r.result != Ok || !audio_format(r.width, r.height) || !r.bytes || r.bytes > kPcmBytes || r.bytes % (2 * r.height))
            return MF_E_INVALID_STREAM_DATA;
        if (r.pts < INT64_MIN / 10 || r.pts > INT64_MAX / 10) return MF_E_INVALID_TIMESTAMP;
        frame_ = r;
        return S_OK;
    }

    HRESULT deliver(MFT_OUTPUT_DATA_BUFFER& out) {
        const DWORD bytes = floating_ ? frame_.bytes * 2 : frame_.bytes;
        ComPtr<IMFSample> created;
        IMFSample* sample = out.pSample;
        if (!sample) {
            CHECK_HR(MFCreateSample(&created));
            sample = created.Get();
        }
        DWORD count;
        CHECK_HR(sample->GetBufferCount(&count));
        if (count > 1) return E_INVALIDARG;
        ComPtr<IMFMediaBuffer> buffer;
        if (!count) {
            CHECK_HR(MFCreateMemoryBuffer(bytes, &buffer));
            CHECK_HR(sample->AddBuffer(buffer.Get()));
        } else {
            CHECK_HR(sample->GetBufferByIndex(0, &buffer));
        }

        BYTE* dst;
        DWORD capacity;
        CHECK_HR(buffer->Lock(&dst, &capacity, nullptr));
        if (capacity >= bytes) {
            if (floating_) {
                // The caller's buffer need not be float-aligned.
                for (DWORD i = 0; i < frame_.bytes / 2; ++i) {
                    const float value = pcm_[i] * (1.0f / 32768.0f);
                    std::memcpy(dst + i * sizeof(float), &value, sizeof value);
                }
            } else std::memcpy(dst, pcm_.get(), bytes);
        }
        CHECK_HR(buffer->Unlock());
        if (capacity < bytes) return MF_E_BUFFERTOOSMALL;
        CHECK_HR(buffer->SetCurrentLength(bytes));

        // AAC output is ordered. Restore the original 100 ns timestamp including
        // its last digit, consuming duplicate timestamps in submission order.
        const auto it = std::find_if(times_.begin(), times_.end(), [this](const Time& t) { return t.pts / 10 == frame_.pts; });
        const LONGLONG samples = frame_.bytes / (channels_ * 2);
        Time time{frame_.pts * 10, (samples * 10000000LL + rate_ / 2) / rate_, 0};
        if (it != times_.end()) time = *it;
        CHECK_HR(sample->SetSampleTime(time.pts));
        CHECK_HR(sample->SetSampleDuration(time.duration));
        CHECK_HR(sample->SetUINT32(MFSampleExtension_CleanPoint, TRUE));
        CHECK_HR(sample->SetUINT32(MFSampleExtension_Discontinuity, time.discontinuity));
        if (created) out.pSample = created.Detach();
        if (it != times_.end()) times_.erase(times_.begin(), it + 1);
        frame_ = {};
        return S_OK;
    }
};
