// What programs for calls ask of the sound devices before and while they use the microphone: both roles, the device's properties, the
// client's, the session's, and Windows' own canceller of echoes. Nothing here needs the microphone to be allowed.
#include <initguid.h>
#include <windows.h>
#include <audiopolicy.h>
#include <dmo.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <propsys.h>
#include <stdio.h>

DEFINE_GUID(kAec, 0x745057C7, 0xF353, 0x4F2D, 0xA7, 0xEE, 0x58, 0x43, 0x44, 0x77, 0x73, 0x0E);  // CLSID_CWMAudioAEC
static const PROPERTYKEY kAecMode = {{0x6f52c567, 0x0360, 0x4bd2, {0x96, 0x17, 0xcc, 0xbf, 0x14, 0x21, 0xc9, 0x39}}, 2};
static const PROPERTYKEY kAecSource = {{0x6f52c567, 0x0360, 0x4bd2, {0x96, 0x17, 0xcc, 0xbf, 0x14, 0x21, 0xc9, 0x39}}, 3};
static const PROPERTYKEY kAecDevices = {{0x6f52c567, 0x0360, 0x4bd2, {0x96, 0x17, 0xcc, 0xbf, 0x14, 0x21, 0xc9, 0x39}}, 4};

struct Events : IAudioSessionEvents {
    LONG refs = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(IAudioSessionEvents)) return *out = nullptr, E_NOINTERFACE;
        *out = this, ++refs;
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float v, WINBOOL m, LPCGUID) override {
        volume = v, mute = m;
        SetEvent(told);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD, float *, DWORD, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState s) override {
        state = s;
        SetEvent(changed);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override { return S_OK; }
    float volume = -1;
    int mute = -1, state = -1;
    HANDLE told = CreateEventW(nullptr, FALSE, FALSE, nullptr), changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
};

static void device(IMMDeviceEnumerator *all, EDataFlow flow) {
    printf("%s\n", flow == eCapture ? "the microphone" : "the speakers");
    IMMDevice *d = nullptr, *other = nullptr;
    HRESULT hr = all->GetDefaultAudioEndpoint(flow, eCommunications, &d);
    printf("  for calls: %08lx\n", hr);
    if (FAILED(hr)) return;
    all->GetDefaultAudioEndpoint(flow, eConsole, &other);
    LPWSTR id = nullptr, id2 = nullptr;
    d->GetId(&id), other->GetId(&id2);
    printf("  its name is of a %s, the same for all: %d\n", !wcsncmp(id, flow == eCapture ? L"{0.0.1.00000000}.{" : L"{0.0.0.00000000}.{", 18) ? "device" : "?", !wcscmp(id, id2));

    IPropertyStore *store = nullptr;
    d->OpenPropertyStore(STGM_READ, &store);
    const struct { const char *what; PROPERTYKEY key; } keys[] = {{"friendly name", PKEY_Device_FriendlyName}, {"description", PKEY_Device_DeviceDesc},
        {"adapter", PKEY_DeviceInterface_FriendlyName}, {"enumerator", PKEY_Device_EnumeratorName}, {"instance", PKEY_Device_InstanceId},
        {"form factor", PKEY_AudioEndpoint_FormFactor}, {"format", PKEY_AudioEngine_DeviceFormat}, {"jack", PKEY_AudioEndpoint_JackSubType}};
    for (auto &k : keys) {
        PROPVARIANT v;
        PropVariantInit(&v);
        hr = store->GetValue(k.key, &v);
        printf("  %s: %08lx type %d\n", k.what, hr, v.vt);
        PropVariantClear(&v);
    }
    PROPVARIANT v;
    PropVariantInit(&v);
    v.vt = VT_UI4;
    printf("  written to: %08lx\n", store->SetValue(PKEY_AudioEndpoint_FormFactor, v));

    IAudioClient2 *c = nullptr;
    hr = d->Activate(__uuidof(IAudioClient2), CLSCTX_ALL, nullptr, (void **)&c);
    printf("  a client: %08lx\n", hr);
    if (FAILED(hr)) return;
    AudioClientProperties p{};
    p.cbSize = 7;
    p.eCategory = AudioCategory_Communications;
    printf("  properties of no size: %08lx\n", c->SetClientProperties(&p));
    p.cbSize = sizeof p;
    printf("  for communications: %08lx\n", c->SetClientProperties(&p));
    p.eCategory = (AUDIO_STREAM_CATEGORY)99;
    printf("  for nothing known: %08lx\n", c->SetClientProperties(&p));
    WAVEFORMATEX *mix = nullptr, *close = nullptr;
    hr = c->GetMixFormat(&mix);
    printf("  its format: %08lx, %d bits, tag %04x\n", hr, mix->wBitsPerSample, mix->wFormatTag);
    WAVEFORMATEX mono = {WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
    hr = c->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, &mono, &close);
    printf("  16000 Hz, 16 bits: %08lx, another: %d\n", hr, close != nullptr);
    UINT32 n;
    void *none = nullptr;
    printf("  before it is ready: %08lx %08lx %08lx %08lx\n", c->GetBufferSize(&n), c->GetCurrentPadding(&n), c->Start(), c->GetService(__uuidof(IAudioSessionControl), &none));
    IAudioClient3 *c3 = nullptr;
    c->QueryInterface(__uuidof(IAudioClient3), (void **)&c3);
    UINT32 usual = 0, step = 0, least = 0, most = 0;
    hr = c3->GetSharedModeEnginePeriod(mix, &usual, &step, &least, &most);
    printf("  periods: %08lx, a hundredth of a second: %d, in order: %d\n", hr, usual == mix->nSamplesPerSec / 100, least && least <= usual && usual <= most && step);
    hr = c3->GetSharedModeEnginePeriod(&mono, &usual, &step, &least, &most);
    printf("  of another format: %08lx\n", hr);
}

int main(int argc, char **) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *all = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&all);
    printf("devices: %08lx\n", hr);
    device(all, eRender);
    device(all, eCapture);

    IMMDevice *d = nullptr;
    all->GetDefaultAudioEndpoint(eRender, eCommunications, &d);
    IAudioClient2 *c = nullptr;
    d->Activate(__uuidof(IAudioClient2), CLSCTX_ALL, nullptr, (void **)&c);
    WAVEFORMATEX *mix = nullptr;
    c->GetMixFormat(&mix);
    AudioClientProperties p{};
    p.cbSize = sizeof p;
    p.eCategory = AudioCategory_Communications;
    c->SetClientProperties(&p);
    printf("the voice of the other side\n");
    hr = c->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_NOPERSIST, 0, 0, mix, nullptr);
    printf("  ready: %08lx, again: %08lx\n", hr, c->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 0, 0, mix, nullptr));
    if (FAILED(hr)) return 1;
    printf("  properties when it is ready: %08lx\n", c->SetClientProperties(&p));
    printf("  without its event: %08lx\n", c->Start());
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    c->SetEventHandle(event);
    void *none = nullptr;
    printf("  to record from it: %08lx\n", c->GetService(__uuidof(IAudioCaptureClient), &none));
    IAudioSessionControl *s = nullptr;
    IAudioSessionControl2 *s2 = nullptr;
    printf("  session: %08lx", c->GetService(__uuidof(IAudioSessionControl), (void **)&s));
    printf(" %08lx\n", s->QueryInterface(__uuidof(IAudioSessionControl2), (void **)&s2));
    DWORD pid = 0;
    hr = s2->GetProcessId(&pid);
    printf("  of this process: %08lx %d, of the system: %08lx\n", hr, pid == GetCurrentProcessId(), s2->IsSystemSoundsSession());
    printf("  not to be made quieter: %08lx\n", s2->SetDuckingPreference(TRUE));
    LPWSTR id = nullptr, one = nullptr;
    s2->GetSessionIdentifier(&id), s2->GetSessionInstanceIdentifier(&one);
    printf("  names: of the program %d, the one is longer: %d, and begins alike: %d\n", wcsstr(id, L".exe%b{") != nullptr, wcslen(one) > wcslen(id), !wcsncmp(id, one, wcslen(id)));
    Events events;
    printf("  who hears of it: %08lx\n", s->RegisterAudioSessionNotification(&events));
    ISimpleAudioVolume *volume = nullptr;
    c->GetService(__uuidof(ISimpleAudioVolume), (void **)&volume);
    volume->SetMasterVolume(0.5f, nullptr);
    DWORD wait = WaitForSingleObject(events.told, 2000);
    printf("  a volume of half: told %d, %.2f %d\n", wait == WAIT_OBJECT_0, events.volume, events.mute);
    volume->SetMasterVolume(1, nullptr);
    WaitForSingleObject(events.told, 2000);
    hr = c->Start();
    wait = WaitForSingleObject(events.changed, 2000);
    printf("  started: %08lx, told %d, state %d\n", hr, wait == WAIT_OBJECT_0, events.state);
    printf("  its event comes: %d\n", WaitForSingleObject(event, 2000) == WAIT_OBJECT_0 && WaitForSingleObject(event, 2000) == WAIT_OBJECT_0);
    c->Stop();
    wait = WaitForSingleObject(events.changed, 5000);
    printf("  stopped: told %d, state %d\n", wait == WAIT_OBJECT_0, events.state);
    hr = s->UnregisterAudioSessionNotification(&events);
    volume->SetMasterVolume(0.25f, nullptr);
    printf("  nobody hears of it: %08lx, told %d\n", hr, WaitForSingleObject(events.told, 300) == WAIT_OBJECT_0);
    volume->SetMasterVolume(1, nullptr);

    // The microphone has sessions of its own.
    IAudioSessionManager2 *manager = nullptr;
    IMMDevice *m = nullptr;
    all->GetDefaultAudioEndpoint(eCapture, eCommunications, &m);
    m->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void **)&manager);
    IAudioSessionControl *own = nullptr;
    IAudioSessionControl2 *own2 = nullptr;
    manager->GetAudioSessionControl(nullptr, 0, &own);
    own->QueryInterface(__uuidof(IAudioSessionControl2), (void **)&own2);
    LPWSTR name = nullptr;
    own2->GetSessionIdentifier(&name);
    printf("the microphone's session is another: %d\n", wcscmp(name, id) != 0);

    // A packet says when it was recorded, by which a canceller of echoes knows what was heard meanwhile. What plays is recorded here.
    IAudioClient *listen = nullptr;
    d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)&listen);
    listen->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 5000000, 0, mix, nullptr);
    IAudioCaptureClient *packets = nullptr;
    listen->GetService(__uuidof(IAudioCaptureClient), (void **)&packets);
    IAudioRenderClient *render = nullptr;
    c->GetService(__uuidof(IAudioRenderClient), (void **)&render);
    c->Start(), listen->Start();
    UINT32 there = 0;
    const ULONGLONG begin = GetTickCount64();
    while (GetTickCount64() - begin < 400) {  // silence, without a gap
        UINT32 room = 0, used = 0;
        BYTE *data;
        c->GetBufferSize(&room), c->GetCurrentPadding(&used);
        if (room > used && SUCCEEDED(render->GetBuffer(room - used, &data))) render->ReleaseBuffer(room - used, AUDCLNT_BUFFERFLAGS_SILENT);
        Sleep(5);
    }
    BYTE *data = nullptr;
    DWORD flags = 0;
    UINT64 position = 0, when = 0;
    hr = packets->GetBuffer(&data, &there, &flags, &position, &when);
    LARGE_INTEGER f100, now;
    QueryPerformanceFrequency(&f100), QueryPerformanceCounter(&now);
    const double ago = now.QuadPart * 1e3 / f100.QuadPart - when / 1e4;
    printf("a packet that waited: %08lx, of a hundredth of a second: %d, recorded long ago: %d\n", hr, there == mix->nSamplesPerSec / 100, ago > 200 && ago < 1000);
    listen->Stop(), c->Stop();

    printf("the canceller of echoes\n");
    IMediaObject *aec = nullptr;
    hr = CoCreateInstance(kAec, nullptr, CLSCTX_INPROC_SERVER, IID_IMediaObject, (void **)&aec);
    printf("  there: %08lx\n", hr);
    if (FAILED(hr)) return 0;
    IPropertyStore *store = nullptr;
    printf("  its settings: %08lx\n", aec->QueryInterface(__uuidof(IPropertyStore), (void **)&store));
    PROPVARIANT v;
    PropVariantInit(&v);
    v.vt = VT_I4, v.lVal = 0;  // one channel, echoes cancelled
    printf("  mode: %08lx", store->SetValue(kAecMode, v));
    v.lVal = 0;
    printf(", devices: %08lx", store->SetValue(kAecDevices, v));
    v.vt = VT_BOOL, v.boolVal = VARIANT_TRUE;
    printf(", it records by itself: %08lx\n", store->SetValue(kAecSource, v));
    DWORD in = 9, out = 9;
    aec->GetStreamCount(&in, &out);
    printf("  streams: %lu in, %lu out\n", in, out);
    DMO_MEDIA_TYPE t{};
    WAVEFORMATEX wanted = {WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
    t.majortype = {0x73647561, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
    t.subtype = {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
    t.formattype = {0x05589f81, 0xc356, 0x11ce, {0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a}};
    t.bFixedSizeSamples = TRUE, t.lSampleSize = 2, t.cbFormat = sizeof wanted, t.pbFormat = (BYTE *)&wanted;
    printf("  16000 Hz: %08lx\n", aec->SetOutputType(0, &t, 0));

    if (argc < 2) return 0;  // only when asked: the microphone itself, which somebody has to allow
    printf("the microphone is used\n");
    printf("  ready: %08lx\n", aec->AllocateStreamingResources());
    struct Buffer : IMediaBuffer {
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **out) override { return *out = this, S_OK; }
        ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
        ULONG STDMETHODCALLTYPE Release() override { return 1; }
        HRESULT STDMETHODCALLTYPE SetLength(DWORD n) override { return used = n, S_OK; }
        HRESULT STDMETHODCALLTYPE GetMaxLength(DWORD *n) override { return *n = sizeof data, S_OK; }
        HRESULT STDMETHODCALLTYPE GetBufferAndLength(BYTE **p, DWORD *n) override {
            if (p) *p = data;
            if (n) *n = used;
            return S_OK;
        }
        BYTE data[32000];
        DWORD used = 0;
    } buffer;
    DWORD bytes = 0;
    HRESULT last = S_OK;
    for (ULONGLONG begin2 = GetTickCount64(); GetTickCount64() - begin2 < 2000;) {
        DMO_OUTPUT_DATA_BUFFER o{};
        o.pBuffer = &buffer, buffer.used = 0;
        DWORD status;
        if (FAILED(last = aec->ProcessOutput(0, 1, &o, &status))) break;
        bytes += buffer.used;
        Sleep(10);
    }
    printf("  in two seconds: %08lx, %lu bytes\n", last, bytes);
    aec->FreeStreamingResources();
    IAudioClient2 *voice = nullptr;
    m->Activate(__uuidof(IAudioClient2), CLSCTX_ALL, nullptr, (void **)&voice);
    voice->SetClientProperties(&p);
    hr = voice->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_NOPERSIST | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 0, 0, &wanted, nullptr);
    voice->SetEventHandle(event);
    IAudioCaptureClient *frames = nullptr;
    printf("  by events: %08lx %08lx %08lx\n", hr, voice->GetService(__uuidof(IAudioCaptureClient), (void **)&frames), voice->Start());
    UINT32 got = 0;
    for (int i = 0; i < 100 && WaitForSingleObject(event, 1000) == WAIT_OBJECT_0; ++i)
        while (frames->GetBuffer(&data, &there, &flags, &position, &when) == S_OK) got += there, frames->ReleaseBuffer(there);
    printf("  in a hundred of them: %u\n", got);
}
