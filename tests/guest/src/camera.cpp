// A camera as programs find it, in the newer way (Media Foundation) and the older one (DirectShow): its name, the sizes it offers, and
// pictures of it with the right colours and the right way up. The picture is the test one of driver/camera_host/main.cpp: white, red,
// green and blue beside each other above black.
#include <initguid.h>
#include <windows.h>
#include <dshow.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <stdio.h>

static const char *name_of(DWORD c) {
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    auto hi = [](int v) { return v > 180; };
    auto lo = [](int v) { return v < 70; };
    return hi(r) && hi(g) && hi(b) ? "white" : lo(r) && lo(g) && lo(b) ? "black" : hi(r) && lo(g) && lo(b) ? "red" :
           lo(r) && hi(g) && lo(b) ? "green" : lo(r) && lo(g) && hi(b) ? "blue" : "another";
}
static void look(const DWORD *p, int w, int h, int stride) {  // the first row of the picture, and from one to the next, in pixels
    printf("    ");
    for (int i = 0; i < 4; ++i) printf("%s ", name_of(p[h / 4 * stride + w * (2 * i + 1) / 8]));
    printf("above %s\n", name_of(p[h * 3 / 4 * stride + w / 2]));
}

static void foundation() {
    printf("Media Foundation\n");
    MFStartup(MF_VERSION);
    IMFAttributes *a = nullptr;
    MFCreateAttributes(&a, 1);
    a->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    IMFActivate **all = nullptr;
    UINT32 n = 0;
    HRESULT hr = MFEnumDeviceSources(a, &all, &n);
    printf("  %08lx, cameras: %u\n", hr, n);
    if (!n) return;
    WCHAR name[64] = L"";
    all[0]->GetString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, name, 64, nullptr);
    printf("  %ls\n", name);
    for (int i = 0; i < 2; ++i) {
        IMFMediaSource *source = nullptr;
        hr = all[0]->ActivateObject(IID_PPV_ARGS(&source));
        IMFAttributes *how = nullptr;
        MFCreateAttributes(&how, 1);
        how->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        IMFSourceReader *reader = nullptr;
        if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromMediaSource(source, how, &reader);
        if (FAILED(hr)) {
            printf("  no reader: %08lx\n", hr);
            return;
        }
        IMFMediaType *t;
        for (DWORD k = 0; !i && SUCCEEDED(reader->GetNativeMediaType(0, k, &t)); ++k) {
            UINT32 w = 0, h = 0;
            MFGetAttributeSize(t, MF_MT_FRAME_SIZE, &w, &h);
            printf("  offers %ux%u\n", w, h);
            t->Release();
        }
        reader->GetNativeMediaType(0, i, &t);
        UINT32 w = 0, h = 0;
        MFGetAttributeSize(t, MF_MT_FRAME_SIZE, &w, &h);
        hr = reader->SetCurrentMediaType(0, nullptr, t);
        t->Release();
        MFCreateMediaType(&t);
        t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        HRESULT rgb = reader->SetCurrentMediaType(0, nullptr, t);
        t->Release();
        printf("  %ux%u: %08lx, as RGB32 %08lx\n", w, h, hr, rgb);
        int got = 0;
        LONGLONG last = -1;
        bool forward = true;
        for (int tries = 0; got < 5 && tries < 50; ++tries) {
            DWORD stream, flags;
            LONGLONG time;
            IMFSample *s = nullptr;
            hr = reader->ReadSample(0, 0, &stream, &flags, &time, &s);
            if (FAILED(hr)) break;
            if (!s) continue;
            forward = forward && time > last;
            last = time;
            if (++got == 5) {
                IMFMediaBuffer *b;
                BYTE *p;
                DWORD len;
                s->ConvertToContiguousBuffer(&b);
                b->Lock(&p, nullptr, &len);
                printf("  bytes right: %d\n", len == w * h * 4);
                reader->GetCurrentMediaType(0, &t);
                LONG stride = (LONG)MFGetAttributeUINT32(t, MF_MT_DEFAULT_STRIDE, w * 4) / 4;
                t->Release();
                const DWORD *pixels = (const DWORD *)p;
                if (stride < 0) pixels += (h - 1) * -stride;
                look(pixels, w, h, stride);
                b->Unlock(), b->Release();
            }
            s->Release();
        }
        printf("  pictures: %d, %08lx, their times go on: %d\n", got, hr, forward);
        reader->Release();
        source->Shutdown(), source->Release(), how->Release();
        all[0]->ShutdownObject();
    }
    for (UINT32 i = 0; i < n; ++i) all[i]->Release();
    CoTaskMemFree(all), a->Release();
    MFShutdown();
}

// The end of a graph of its own: a filter with one pin that takes what it is given.
struct End final : IBaseFilter, IPin, IMemInputPin {
    AM_MEDIA_TYPE type = {};
    IPin *from = nullptr;
    IMemAllocator *pool = nullptr;
    volatile LONG count = 0;
    HANDLE enough = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    BYTE *copy = nullptr;
    long bytes = 0;

    STDMETHODIMP QueryInterface(REFIID id, void **out) override {
        if (id == IID_IMemInputPin) *out = static_cast<IMemInputPin *>(this);
        else if (id == IID_IPin || id == IID_IUnknown) *out = static_cast<IPin *>(this);
        else if (id == IID_IBaseFilter) *out = static_cast<IBaseFilter *>(this);
        else return *out = nullptr, E_NOINTERFACE;
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    // IBaseFilter: not asked here
    STDMETHODIMP GetClassID(CLSID *) override { return E_NOTIMPL; }
    STDMETHODIMP Stop() override { return S_OK; }
    STDMETHODIMP Pause() override { return S_OK; }
    STDMETHODIMP Run(REFERENCE_TIME) override { return S_OK; }
    STDMETHODIMP GetState(DWORD, FILTER_STATE *) override { return E_NOTIMPL; }
    STDMETHODIMP SetSyncSource(IReferenceClock *) override { return S_OK; }
    STDMETHODIMP GetSyncSource(IReferenceClock **) override { return E_NOTIMPL; }
    STDMETHODIMP EnumPins(IEnumPins **) override { return E_NOTIMPL; }
    STDMETHODIMP FindPin(LPCWSTR, IPin **) override { return E_NOTIMPL; }
    STDMETHODIMP QueryFilterInfo(FILTER_INFO *) override { return E_NOTIMPL; }
    STDMETHODIMP JoinFilterGraph(IFilterGraph *, LPCWSTR) override { return S_OK; }
    STDMETHODIMP QueryVendorInfo(LPWSTR *) override { return E_NOTIMPL; }
    // IPin
    STDMETHODIMP Connect(IPin *, const AM_MEDIA_TYPE *) override { return E_UNEXPECTED; }
    STDMETHODIMP ReceiveConnection(IPin *p, const AM_MEDIA_TYPE *t) override {
        type = *t;
        type.pbFormat = (BYTE *)CoTaskMemAlloc(t->cbFormat);
        memcpy(type.pbFormat, t->pbFormat, t->cbFormat);
        from = p;
        return S_OK;
    }
    STDMETHODIMP Disconnect() override { return S_OK; }
    STDMETHODIMP ConnectedTo(IPin **) override { return E_NOTIMPL; }
    STDMETHODIMP ConnectionMediaType(AM_MEDIA_TYPE *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryPinInfo(PIN_INFO *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryDirection(PIN_DIRECTION *d) override { return *d = PINDIR_INPUT, S_OK; }
    STDMETHODIMP QueryId(LPWSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryAccept(const AM_MEDIA_TYPE *) override { return S_OK; }
    STDMETHODIMP EnumMediaTypes(IEnumMediaTypes **) override { return E_NOTIMPL; }
    STDMETHODIMP QueryInternalConnections(IPin **, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP EndOfStream() override { return S_OK; }
    STDMETHODIMP BeginFlush() override { return S_OK; }
    STDMETHODIMP EndFlush() override { return S_OK; }
    STDMETHODIMP NewSegment(REFERENCE_TIME, REFERENCE_TIME, double) override { return S_OK; }
    // IMemInputPin
    STDMETHODIMP GetAllocator(IMemAllocator **out) override {
        if (!pool) CoCreateInstance(CLSID_MemoryAllocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pool));
        *out = pool;
        if (pool) pool->AddRef();
        return pool ? S_OK : VFW_E_NO_ALLOCATOR;
    }
    STDMETHODIMP NotifyAllocator(IMemAllocator *, BOOL) override { return S_OK; }
    STDMETHODIMP GetAllocatorRequirements(ALLOCATOR_PROPERTIES *) override { return E_NOTIMPL; }
    STDMETHODIMP Receive(IMediaSample *s) override {
        if (InterlockedIncrement(&count) == 5) {
            BYTE *p;
            s->GetPointer(&p);
            bytes = s->GetActualDataLength();
            copy = (BYTE *)malloc(bytes);
            memcpy(copy, p, bytes);
            SetEvent(enough);
        }
        return S_OK;
    }
    STDMETHODIMP ReceiveMultiple(IMediaSample **s, long n, long *done) override {
        for (*done = 0; *done < n; ++*done) Receive(s[*done]);
        return S_OK;
    }
    STDMETHODIMP ReceiveCanBlock() override { return S_FALSE; }
};

static void direct_show() {
    printf("DirectShow\n");
    ICreateDevEnum *devices = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices));
    IEnumMoniker *all = nullptr;
    if (SUCCEEDED(hr)) hr = devices->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &all, 0);
    IMoniker *m = nullptr;
    printf("  %08lx, a camera: %d\n", hr, all && all->Next(1, &m, nullptr) == S_OK);
    if (!m) return;
    IPropertyBag *bag;
    m->BindToStorage(nullptr, nullptr, IID_PPV_ARGS(&bag));
    VARIANT v;
    VariantInit(&v);
    bag->Read(L"FriendlyName", &v, nullptr);
    printf("  %ls\n", v.bstrVal);
    VariantClear(&v), bag->Release();
    for (int i = 0; i < 3; ++i) {  // RGB32 as it comes, 1280x720 in YUY2, RGB32 from the top down
        IBaseFilter *camera = nullptr;
        m->BindToObject(nullptr, nullptr, IID_PPV_ARGS(&camera));
        IEnumPins *pins;
        IPin *pin = nullptr;
        camera->EnumPins(&pins);
        pins->Next(1, &pin, nullptr);
        pins->Release();
        IAMStreamConfig *config;
        pin->QueryInterface(IID_PPV_ARGS(&config));
        int count = 0, size = 0;
        config->GetNumberOfCapabilities(&count, &size);
        for (int k = 0; k < count; ++k) {
            AM_MEDIA_TYPE *t;
            VIDEO_STREAM_CONFIG_CAPS caps;
            config->GetStreamCaps(k, &t, (BYTE *)&caps);
            auto *f = (VIDEOINFOHEADER *)t->pbFormat;
            bool yuy2 = t->subtype == MEDIASUBTYPE_YUY2;
            if (!i) printf("  offers %ldx%ld %s\n", f->bmiHeader.biWidth, f->bmiHeader.biHeight, yuy2 ? "YUY2" : "RGB32");
            if (i == 1 && yuy2 && f->bmiHeader.biWidth == 1280) printf("  set: %08lx\n", config->SetFormat(t));
            if (i == 2 && !yuy2 && f->bmiHeader.biWidth == 640) {
                f->bmiHeader.biHeight = -f->bmiHeader.biHeight;
                printf("  set: %08lx\n", config->SetFormat(t));
            }
        }
        End end;
        hr = pin->Connect(&end, nullptr);
        camera->Run(0);
        DWORD waited = WaitForSingleObject(end.enough, 10000);
        camera->Stop();
        LONG after = end.count;
        Sleep(200);
        auto &b = ((VIDEOINFOHEADER *)end.type.pbFormat)->bmiHeader;
        printf("  %ldx%ld, %u bits: %08lx, pictures: %d, none after the end: %d, bytes right: %d\n", b.biWidth, b.biHeight, b.biBitCount, hr,
               waited == 0, after == end.count, end.bytes == b.biWidth * labs(b.biHeight) * b.biBitCount / 8);
        if (waited == 0 && b.biBitCount == 32) {
            const DWORD *p = (const DWORD *)end.copy;
            if (b.biHeight > 0) look(p + (b.biHeight - 1) * b.biWidth, b.biWidth, b.biHeight, -b.biWidth);
            else look(p, b.biWidth, -b.biHeight, b.biWidth);
        } else if (waited == 0) {
            const BYTE *p = end.copy + b.biHeight / 4 * b.biWidth * 2;
            printf("    Y");
            for (int k = 0; k < 4; ++k) printf(" %u", p[b.biWidth * (2 * k + 1) / 8 * 2]);
            printf(" above %u\n", end.copy[b.biHeight * 3 / 4 * b.biWidth * 2]);
        }
        pin->Disconnect();
        config->Release(), pin->Release(), camera->Release();
    }
    m->Release(), all->Release(), devices->Release();
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    foundation();
    direct_show();
}
